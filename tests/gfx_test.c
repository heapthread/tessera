/* Host test for the gfx layer: pixel-exact checks against fb_put, clipping, formats, double buffering with a fake PDC,
 * and renders the home screens to build/gfx_*.ppm for visual inspection. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"
#include "ui.h"
#include "home_view.h"
#include "hw/lcd.h"

static uint32_t now_ms;
/* fake PDC: every 17 ms of fake time a "vblank" happens: it applies the requested select to bit 4 (if fake_bit4) and the beam
 * counter VCount (0x54, if fake_vc) runs 0..~400 and wraps. */
static uint32_t *fake_regs; static int fake_bit4, fake_vc, fake_pend; static uint32_t fake_period = 17;
uint32_t gfx_ms(void) { return now_ms; }
uint32_t gfx_us(void) { return now_ms * 1000u; }
void gfx_sleep_ms(uint32_t ms)
{
    uint32_t t = now_ms + (ms ? ms : 1);
    if (fake_regs) for (uint32_t m = now_ms + 1; m <= t; m++) {
        if (m % fake_period == 0 && fake_bit4) fake_regs[0x78 / 4] = (fake_regs[0x78 / 4] & ~0x10u) | ((uint32_t)fake_pend << 4);
        if (fake_vc) fake_regs[0x54 / 4] = (m % fake_period) * 25u;
    }
    now_ms = t;
}
static void fake_write(volatile uint32_t *regs, uint32_t off, uint32_t v)
{
    if (off == 0x78) fake_pend = (int)(v & 1u);
    regs[off / 4] = off == 0x78 ? (v & 1u) | (regs[off / 4] & 0x10u) : v;
}

uint32_t gfx_selftest_hash(uint8_t *scratch);

static fb_t mk(uint32_t fmt, uint32_t w, uint32_t h, uint8_t *mem)
{
    fb_t f; f.format = fmt; f.bpp = fmt == PDC_FMT_RGBA8 ? 4 : fmt == PDC_FMT_RGB8 ? 3 : 2;
    f.stride = h * f.bpp; f.width = w; f.height = h; f.base = mem; return f;
}

static void check_fill_vs_put(uint32_t fmt)
{
    static uint8_t a[400 * 240 * 4 + 16], b[400 * 240 * 4 + 16];
    fb_t fa = mk(fmt, 400, 240, a + 0), fb_ = mk(fmt, 400, 240, b + 0);
    memset(a, 0, sizeof a); memset(b, 0, sizeof b);
    static const int32_t rects[][4] = { {0,0,400,240}, {3,5,17,23}, {-5,-5,20,20}, {390,230,50,50}, {100,1,1,238}, {7,7,0,5}, {50,50,1,1}, {201,3,63,7} };
    for (unsigned r = 0; r < sizeof rects / sizeof rects[0]; r++) {
        uint32_t col = 0x102030u * (r + 1) + 0x0A0B0Cu;
        fb_fill_rect(&fa, rects[r][0], rects[r][1], rects[r][2], rects[r][3], col);
        for (int32_t x = rects[r][0]; x < rects[r][0] + rects[r][2]; x++)
            for (int32_t y = rects[r][1]; y < rects[r][1] + rects[r][3]; y++)
                if (x >= 0 && y >= 0 && x < 400 && y < 240) fb_put(&fb_, (uint32_t)x, (uint32_t)y, col);
    }
    assert(memcmp(a, b, 400 * 240 * fa.bpp) == 0);
    if (fmt == PDC_FMT_RGB8) for (int off = 1; off < 4; off++) {      /* 3 byte pixels hit every word phase */
        fb_t fm = mk(fmt, 400, 240, a + off), fn = mk(fmt, 400, 240, b + off);
        memset(a, 0, sizeof a); memset(b, 0, sizeof b);
        fb_fill_rect(&fm, 5, 5, 31, 33, 0xFF8040);
        fb_fill_rect(&fm, 100, 0, 3, 240, 0x102030);
        for (uint32_t x = 5; x < 36; x++) for (uint32_t y = 5; y < 38; y++) fb_put(&fn, x, y, 0xFF8040);
        for (uint32_t x = 100; x < 103; x++) for (uint32_t y = 0; y < 240; y++) fb_put(&fn, x, y, 0x102030);
        assert(memcmp(a, b, 400 * 240 * 3 + 4) == 0);
    }
    /* misaligned base (odd 2-byte offset) must still be correct */
    if (fmt == PDC_FMT_RGB565) {
        fb_t fm = mk(fmt, 400, 240, a + 2), fn = mk(fmt, 400, 240, b + 2);
        memset(a, 0, sizeof a); memset(b, 0, sizeof b);
        fb_fill_rect(&fm, 5, 5, 31, 33, 0xFF8040);
        for (uint32_t x = 5; x < 36; x++) for (uint32_t y = 5; y < 38; y++) fb_put(&fn, x, y, 0xFF8040);
        assert(memcmp(a, b, 400 * 240 * 2 + 2) == 0);
    }
}

static void check_gfx(uint32_t fmt)
{
    static uint8_t mem[400 * 240 * 4];
    fb_t f = mk(fmt, 400, 240, mem);
    gfx_t g; gfx_init_single(&g, &f);
    gfx_clear(&g, 0x000000);
    gfx_clip(&g, 10, 10, 20, 20);
    gfx_fill(&g, 0, 0, 400, 240, 0xFF0000);
    assert(gfx_getpixel(&g, 9, 9) == 0 && gfx_getpixel(&g, 10, 10) != 0 && gfx_getpixel(&g, 29, 29) != 0 && gfx_getpixel(&g, 30, 30) == 0);
    gfx_noclip(&g);
    gfx_clear(&g, 0xFFFFFF);
    gfx_fill_alpha(&g, 0, 0, 10, 10, 0x000000, 128);
    uint32_t c = gfx_getpixel(&g, 5, 5) & 0xFF;
    assert(c > 100 && c < 150);
    gfx_pixel(&g, 399, 239, 0x123456);
    uint32_t v = gfx_getpixel(&g, 399, 239);
    if (fmt == PDC_FMT_RGB565) assert((v >> 16) >= 0x10 - 8 && (v >> 16) <= 0x10 + 8); else assert(v == 0x123456);
    /* gradient: endpoints, monotonic, clipped */
    gfx_vgradient(&g, 0, 0, 400, 240, 0x000000, 0xFF0000);
    assert(gfx_getpixel(&g, 7, 0) == 0 && (gfx_getpixel(&g, 7, 239) >> 16) >= 240 && gfx_getpixel(&g, 399, 120) != 0);
    for (int32_t y = 1; y < 240; y++) assert((gfx_getpixel(&g, 5, y) >> 16) >= (gfx_getpixel(&g, 5, y - 1) >> 16) || fmt == PDC_FMT_RGB565);
    /* text draws something inside its box and nothing outside */
    gfx_clear(&g, 0x000000);
    int32_t x1 = gfx_text(&g, &gfx_font_normal, 20, 20, 0xFFFFFF, "Hello");
    assert(x1 > 20 + 20);
    int lit = 0;
    for (int32_t y = 0; y < 240; y++) for (int32_t x = 0; x < 400; x++) if (gfx_getpixel(&g, x, y)) { lit++; assert(x >= 18 && x < x1 + 3 && y >= 18 && y < 20 + 20); }
    assert(lit > 40);
    /* clipped text must not touch pixels outside the clip */
    gfx_clear(&g, 0x000000); gfx_clip(&g, 0, 0, 30, 240);
    gfx_text(&g, &gfx_font_title, 20, 100, 0xFFFFFF, "WWWW");
    gfx_noclip(&g);
    for (int32_t y = 0; y < 240; y++) for (int32_t x = 30; x < 400; x++) assert(gfx_getpixel(&g, x, y) == 0);
}

static void check_gradient_align(uint32_t fmt)
{
    static uint8_t a[400 * 240 * 4 + 16], b[400 * 240 * 4 + 16];
    fb_t fa = mk(fmt, 400, 240, a + 8), gen_ref;
    gfx_t ga; gfx_init_single(&ga, &fa);
    gfx_vgradient(&ga, 0, 0, 400, 240, 0x203060, 0xF0A010);
    gfx_vgradient(&ga, 10, 7, 33, 101, 0x203060, 0xF0A010);
    gen_ref = fa;
    for (int off = 1; off < 4; off++) {
        if (fmt == PDC_FMT_RGB565 && (off & 1)) continue;      /* 16-bit pixels are always 2-byte aligned on the 3DS */
        fb_t fb_ = mk(fmt, 400, 240, b + 8 + off);
        gfx_t gb; gfx_init_single(&gb, &fb_);
        memset(b, 0, sizeof b);
        gfx_vgradient(&gb, 0, 0, 400, 240, 0x203060, 0xF0A010);
        gfx_vgradient(&gb, 10, 7, 33, 101, 0x203060, 0xF0A010);
        for (int32_t x = 0; x < 400; x += 37) for (int32_t y = 0; y < 240; y++) assert(gfx_getpixel(&ga, x, y) == gfx_getpixel(&gb, x, y));
    }
    (void)gen_ref;
}

static void check_double(void)
{
    static uint8_t vram[5][400 * 240 * 2];
    uint32_t regs[0x100 / 4] = {0};
    fb_t f = mk(PDC_FMT_RGB565, 400, 240, vram[0]);
    uint32_t a0 = (uint32_t)(uintptr_t)vram[0];
    regs[PDC_FB_A_ADDR1 / 4] = a0; regs[PDC_FB_A_ADDR2 / 4] = a0; regs[0x94 / 4] = a0; regs[0x98 / 4] = a0;
    gfx_t g;
    gfx_init_double(&g, &f, regs, 1, vram[1], vram[2], 1);
    assert(g.hwflip && g.mirror_b && g.nbuf == 3 && g.fb.base == vram[1]);
    gfx_clear(&g, 0x00FF00);
    now_ms = 100;
    gfx_present(&g);
    assert(regs[PDC_FB_SELECT / 4] == 1 && regs[PDC_FB_A_ADDR2 / 4] == (uint32_t)(uintptr_t)vram[1] && regs[0x98 / 4] == regs[PDC_FB_A_ADDR2 / 4]);
    assert(g.pend == 1);
    gfx_begin(&g);                                       /* triple buffering: a free buffer exists, no waiting */
    assert(g.fb.base == vram[2] && now_ms == 100);
    gfx_clear(&g, 0xFF0000);
    gfx_present(&g);                                     /* must not replace the unsettled flip: waits one refresh first */
    assert(now_ms >= 118);
    assert(regs[PDC_FB_SELECT / 4] == 0 && regs[PDC_FB_A_ADDR1 / 4] == (uint32_t)(uintptr_t)vram[2]);
    gfx_sync(&g);
    assert(gfx_front_fb(&g).base == vram[2] && g.pend == -1);
    gfx_begin(&g); assert(g.fb.base != vram[2] && g.di != g.disp);
    /* double buffering waits in gfx_begin instead */
    regs[PDC_FB_A_ADDR1 / 4] = a0; regs[PDC_FB_A_ADDR2 / 4] = a0; regs[0x94 / 4] = a0; regs[0x98 / 4] = a0; regs[PDC_FB_SELECT / 4] = 0;
    gfx_init_double(&g, &f, regs, 1, vram[1], 0, 1);
    assert(g.hwflip && g.nbuf == 2);
    gfx_present(&g); uint32_t t0 = now_ms; gfx_begin(&g); assert(now_ms >= t0 + 18 - 1 && g.fb.base == vram[0]);
    /* run-time switch to copy and back */
    regs[PDC_FB_A_ADDR1 / 4] = a0; regs[PDC_FB_A_ADDR2 / 4] = a0; regs[0x94 / 4] = a0; regs[0x98 / 4] = a0; regs[PDC_FB_SELECT / 4] = 0;
    gfx_init_double(&g, &f, regs, 1, vram[1], vram[2], 1);
    gfx_set_hwflip(&g, 0); assert(!g.hwflip && gfx_front_fb(&g).base == vram[0]);
    gfx_set_hwflip(&g, 1); assert(g.hwflip && gfx_front_fb(&g).base == vram[0] && g.nbuf == 3);
    regs[PDC_FB_A_ADDR1 / 4] = 0x1234; regs[PDC_FB_A_ADDR2 / 4] = a0; regs[PDC_FB_SELECT / 4] = 1;
    gfx_init_double(&g, &f, regs, 0, vram[1], 0, 1);
    assert(g.hwflip && g.slot == 1 && g.fb.base == vram[1]);
    gfx_present(&g);
    assert(regs[PDC_FB_SELECT / 4] == 0 && regs[PDC_FB_A_ADDR1 / 4] == (uint32_t)(uintptr_t)vram[1]);
    regs[PDC_FB_A_ADDR1 / 4] = a0; regs[PDC_FB_A_ADDR2 / 4] = a0; regs[PDC_FB_SELECT / 4] = 0;
    regs[0x94 / 4] = a0; regs[0x98 / 4] = a0;
    /* front address does not match what the hardware shows -> copy mode */
    regs[PDC_FB_A_ADDR1 / 4] = 0x4444;
    gfx_init_double(&g, &f, regs, 0, vram[1], 0, 1); assert(!g.hwflip);
    regs[PDC_FB_A_ADDR1 / 4] = a0;
    /* different right-eye address -> copy mode */
    regs[0x94 / 4] = 0x2222;
    gfx_init_double(&g, &f, regs, 1, vram[3], 0, 1);
    assert(!g.hwflip && !strcmp(g.mode, "COPY"));
    gfx_clear(&g, 0x0000FF); gfx_present(&g);
    gfx_t front; gfx_init_single(&front, &f);
    assert(gfx_getpixel(&front, 3, 3) == gfx_getpixel(&g, 3, 3) && (gfx_getpixel(&front, 3, 3) & 0xFF) > 200);
    /* bottom screen ignores B */
    gfx_init_double(&g, &f, regs, 0, vram[3], 0, 1);
    assert(g.hwflip && !g.mirror_b);
    gfx_init_double(&g, &f, regs, 0, vram[3], 0, 0);
    assert(!g.hwflip);
}


/* a launcher view with 8 entries for the Apps page */
static home_apps_t fake_av; static home_app_row_t fake_rows[8]; static uint16_t fake_icon[24 * 24]; static char fake_names[8][64];
static void fake_apps_init(void)
{
    for (int i = 0; i < 576; i++) fake_icon[i] = (uint16_t)(i * 37);
    for (int i = 0; i < 8; i++) {
        snprintf(fake_names[i], sizeof fake_names[i], "App %d with a long name needing fit", i);
        fake_rows[i] = (home_app_row_t){ fake_names[i], "Tessera app  3 KB", "Tessera app", "/tessera/apps/x.elf", "3 KB", i & 1 ? fake_icon : 0, (uint8_t)(1 + i % 3), 1 };
    }
    fake_av = (home_apps_t){ 1, APPS_SCAN_DONE, APPS_RUN_RUNNING, 8, 3, 3, 2, fake_rows, "8 entries", "Running hello  (B = stop)", "loaded at 0x21000000, 12 KB", { "Hello from a Tessera app!", "42 = 42 ok", "3... 2... " }, 3 };
}

/* Damage-tracked drawing must give exactly the same picture as redrawing everything, in both present modes. */
static void state_at(home_t *h, int f)
{
    h->ms = 1000u + (uint32_t)f * 17u; h->sec = h->ms >> 10; h->frame = (uint32_t)f;
    h->fps = 40u + (uint32_t)(f / 7); h->frame_ms = 14u + (uint32_t)(f % 5); h->draw_ms = (uint32_t)(f % 3); h->present_ms = 1; h->wait_ms = 9;
    h->dirty_px = 1000u * (uint32_t)(f % 4); h->switches = 100u + (uint32_t)(f / 11) * 3u; h->pool_free = 3000u + (uint32_t)(f / 13);
    h->bot_ms = (uint32_t)(f % 2);
}

static void check_damage(int hw, int tri)
{
    static uint8_t va[400 * 240 * 2], vb[400 * 240 * 2], vc[400 * 240 * 2], ref[400 * 240 * 2];
    uint32_t regs[0x100 / 4] = {0};
    fb_t f = mk(PDC_FMT_RGB565, 400, 240, va);
    uint32_t a0 = (uint32_t)(uintptr_t)va;
    regs[PDC_FB_A_ADDR1 / 4] = regs[PDC_FB_A_ADDR2 / 4] = regs[0x94 / 4] = regs[0x98 / 4] = a0;
    gfx_t g, full; fb_t fr = mk(PDC_FMT_RGB565, 400, 240, ref); gfx_init_single(&full, &fr);
    home_t h, shown; memset(&h, 0, sizeof h);
    h.mode_top = hw ? "HW FLIP" : "COPY"; h.mode_bot = "COPY"; h.pool_total = 4096; state_at(&h, 0);
    gfx_init_double(&g, &f, regs, 1, vb, tri ? vc : 0, hw);
    assert(g.hwflip == hw);
    gfx_rect_t cur[HOME_MAX_RECTS], todo[GFX_DMG_OUT];
    gfx_dmg_t dmg; gfx_dmg_init(&dmg, 400, 240);
    int full_n = 2;
    shown = h;
    for (int fr_i = 0; fr_i < 120; fr_i++) {
        state_at(&h, fr_i);
        if (fr_i == 30) h.page = HOME_PAGE_GFX;
        if (fr_i == 50) h.page = HOME_PAGE_ABOUT;
        if (fr_i == 70) { h.page = HOME_PAGE_MENU; ui_theme = &ui_theme_light; full_n = 2; }
        if (fr_i == 85) { fake_apps_init(); h.page = HOME_PAGE_APPS; h.apps = &fake_av; }
        if (fr_i >= 85 && fr_i < 110) { h.asel = (fr_i - 85) % 8; h.sd_busy = (fr_i >> 2) & 1; if (fr_i % 7 == 0) { fake_av.gen++; fake_av.nout = (fake_av.nout + 1) % 4; } h.apps_gen = fake_av.gen; }
        if (fr_i == 110) { h.page = HOME_PAGE_MENU; strcpy(h.notice, "Game launching is not available yet"); h.notice_gen++; }
        gfx_begin(&g);
        int n = home_dirty_top(&shown, &h, full_n > 0, cur);
        int m = gfx_dmg_collect(&dmg, g.di, cur, n, todo);
        for (int i = 0; i < m; i++) { gfx_clip(&g, todo[i].x, todo[i].y, todo[i].w, todo[i].h); home_draw_top(&g, &h); }
        gfx_noclip(&g);
        gfx_present_rects(&g, cur, n);
        shown = h; if (full_n) full_n--;
        home_draw_top(&full, &h);
        gfx_sync(&g);
        fb_t scr = gfx_front_fb(&g);
        assert(memcmp(scr.base, ref, sizeof ref) == 0);
        if (fr_i % 3 == 2) now_ms += 40;                  /* sometimes frames come slower than a refresh */
    }
    ui_theme = &ui_theme_dark;
}

static void dump(const char *path, gfx_t *g)
{
    FILE *o = fopen(path, "wb");
    fprintf(o, "P6\n%u %u\n255\n", g->fb.width, g->fb.height);
    for (uint32_t y = 0; y < g->fb.height; y++)
        for (uint32_t x = 0; x < g->fb.width; x++) {
            uint32_t c = gfx_getpixel(g, (int32_t)x, (int32_t)y);
            fputc((c >> 16) & 255, o); fputc((c >> 8) & 255, o); fputc(c & 255, o);
        }
    fclose(o);
}

static void render_all(const char *dir)
{
    static uint8_t mt[400 * 240 * 4], mb[320 * 240 * 4];
    fb_t ft = mk(PDC_FMT_RGB8, 400, 240, mt), fb_ = mk(PDC_FMT_RGB8, 320, 240, mb);
    gfx_t gt, gb; gfx_init_single(&gt, &ft); gfx_init_single(&gb, &fb_);
    home_t h; memset(&h, 0, sizeof h);
    h.ms = 83000; h.frame = 5000; h.fps = 52; h.frame_ms = 19; h.present_ms = 1; h.mode_top = "HW FLIP"; h.mode_bot = "HW FLIP";
    h.pool_total = 4096; h.pool_free = 3880; h.switches = 123456; h.sel = 2;
    char p[256];
    fake_apps_init(); h.apps = &fake_av; h.asel = 3; h.atop = 0; h.sd_busy = 1; h.touch_on = 1;
    for (int pg = 0; pg < 4; pg++) {
        h.page = pg;
        for (int th = 0; th < 2; th++) {
            ui_theme = th ? &ui_theme_light : &ui_theme_dark;
            if (pg == 1 && !th) { home_bench(&gt, &h); }
            home_draw_top(&gt, &h); home_draw_bottom(&gb, &h);
            snprintf(p, sizeof p, "%s/gfx_top_%d_%d.ppm", dir, pg, th); dump(p, &gt);
            snprintf(p, sizeof p, "%s/gfx_bot_%d_%d.ppm", dir, pg, th); dump(p, &gb);
        }
    }
    ui_theme = &ui_theme_dark;
}

static uint8_t scratch_mem[400 * 240 * 3 + 320 * 240 * 2] __attribute__((aligned(4)));

static void vs_reset(uint32_t *regs, uint32_t a0)
{
    memset(regs, 0, 0x100); regs[PDC_FB_A_ADDR1 / 4] = regs[PDC_FB_A_ADDR2 / 4] = regs[0x94 / 4] = regs[0x98 / 4] = a0;
    fake_pend = 0;
}

static void run_frames(gfx_t *g, int n, uint32_t *elapsed)
{
    uint32_t t0 = now_ms;
    for (int i = 0; i < n; i++) { gfx_begin(g); gfx_clear(g, (uint32_t)i * 0x010203u); gfx_present(g); }
    *elapsed = now_ms - t0;
}

static void check_vsync(void)
{
    static uint8_t va[400 * 240 * 2], vb[400 * 240 * 2], vc[400 * 240 * 2];
    uint32_t regs[0x100 / 4];
    fb_t f = mk(PDC_FMT_RGB565, 400, 240, va);
    uint32_t a0 = (uint32_t)(uintptr_t)va, el;
    gfx_pdc_write_hook = fake_write; fake_regs = regs;
    gfx_t g;
    /* 1. VCount works: method 3, one flip per refresh, 100 frames in about 100 refreshes (60 fps) */
    vs_reset(regs, a0); fake_bit4 = 1; fake_vc = 1;
    gfx_init_double(&g, &f, regs, 1, vb, vc, 1);
    assert(g.hwflip && g.method == 3 && g.probe_code == 40 && g.vmax > 300);
    run_frames(&g, 100, &el); 
    assert(el >= 97 * 17 && el <= 101 * 17 + 3);
    /* 2. only the "displayed framebuffer" bit works: method 1 */
    vs_reset(regs, a0); fake_bit4 = 1; fake_vc = 0;
    gfx_init_double(&g, &f, regs, 1, vb, vc, 1);
    assert(g.hwflip && g.method == 1 && g.probe_code == 10);
    run_frames(&g, 100, &el);
    assert(el >= 97 * 17 && el <= 101 * 17 + 3);
    /* 3. neither works: timed fallback, 18 ms per frame, still correct */
    vs_reset(regs, a0); fake_bit4 = 0; fake_vc = 0;
    gfx_init_double(&g, &f, regs, 1, vb, vc, 1);
    assert(g.hwflip && g.method == 0 && g.probe_code == 4112);
    run_frames(&g, 20, &el); assert(el >= 19 * 18);
    /* 4. an indicator that stops working later: falls back to timing instead of hanging */
    vs_reset(regs, a0); fake_bit4 = 0; fake_vc = 1;
    gfx_init_double(&g, &f, regs, 1, vb, vc, 1);
    assert(g.method == 3);
    fake_vc = 0; regs[0x54 / 4] = 7;
    run_frames(&g, 3, &el);
    assert(g.method == 0 && g.fallbacks == 1);
    /* 5. disabled */
    vs_reset(regs, a0); fake_bit4 = 1; fake_vc = 1; gfx_vsync_allowed = 0;
    gfx_init_double(&g, &f, regs, 1, vb, vc, 1);
    assert(g.method == 0 && g.probe_code == 0);
    gfx_vsync_allowed = 1;
    gfx_pdc_write_hook = 0; fake_regs = 0;
}

static void check_damage_bottom(void)
{
    static uint8_t va[320 * 240 * 2], vb[320 * 240 * 2], vc[320 * 240 * 2], ref[320 * 240 * 2];
    uint32_t regs[0x100 / 4] = {0};
    gfx_vsync_allowed = 0;
    fb_t f = mk(PDC_FMT_RGB565, 320, 240, va);
    uint32_t a0 = (uint32_t)(uintptr_t)va;
    regs[PDC_FB_A_ADDR1 / 4] = regs[PDC_FB_A_ADDR2 / 4] = a0;
    gfx_t g, full; fb_t fr = mk(PDC_FMT_RGB565, 320, 240, ref); gfx_init_single(&full, &fr);
    home_t h, shown; memset(&h, 0, sizeof h);
    h.mode_top = h.mode_bot = "HW FLIP"; h.pool_total = 4096;
    gfx_init_double(&g, &f, regs, 0, vb, vc, 1);
    assert(g.hwflip && g.nbuf == 3);
    gfx_rect_t cur[HOME_MAX_RECTS], todo[GFX_DMG_OUT];
    gfx_dmg_t dmg; gfx_dmg_init(&dmg, 320, 240);
    shown = h; int full_n = 1;
    for (int fi = 0; fi < 150; fi++) {
        if (fi % 5 == 0) h.sel = (h.sel + 1) % HOME_ITEM_COUNT;
        if (fi % 17 == 3) h.sel = h.sel ? h.sel - 1 : HOME_ITEM_COUNT - 1;
        if (fi == 60) { h.page = HOME_PAGE_GFX; }
        if (fi == 80) { h.page = HOME_PAGE_MENU; }
        if (fi == 90) { fake_apps_init(); h.apps = &fake_av; h.page = HOME_PAGE_APPS; h.asel = 0; }
        if (fi > 90 && fi < 100) { h.asel = (h.asel + 1 + (fi & 1)) % 8; h.apps_gen = fake_av.gen; if (fi == 95) { fake_av.gen++; h.apps_gen = fake_av.gen; } }
        if (fi == 100) { ui_theme = &ui_theme_light; full_n = 1; h.touch_on = 1; }
        if (fi == 120) { h.page = HOME_PAGE_MENU; }
        home_scroll(&h);
        gfx_begin(&g);
        int n = home_dirty_bottom(&shown, &h, full_n > 0, cur);
        int m = gfx_dmg_collect(&dmg, g.di, cur, n, todo);
        for (int i = 0; i < m; i++) { gfx_clip(&g, todo[i].x, todo[i].y, todo[i].w, todo[i].h); home_draw_bottom(&g, &h); }
        gfx_noclip(&g);
        if (n) gfx_present_rects(&g, cur, n);
        shown = h; if (full_n) full_n--;
        gfx_sync(&g);
        home_draw_bottom(&full, &h);
        assert(memcmp(gfx_front_fb(&g).base, ref, sizeof ref) == 0);
    }
    ui_theme = &ui_theme_dark; gfx_vsync_allowed = 1;
}

static void check_merge(void)
{
    gfx_dmg_t d; gfx_dmg_init(&d, 400, 240);
    gfx_rect_t cur[1] = { { 10, 10, 40, 40 } }, out[GFX_DMG_OUT];
    int n = gfx_dmg_collect(&d, 0, cur, 1, out); (void)n;
    for (int b = 1; b < 3; b++) {              /* the same animated rect for several buffers: only one copy each time */
        n = gfx_dmg_collect(&d, b, cur, 1, out);
    }
    n = gfx_dmg_collect(&d, 0, cur, 1, out);   /* buffer 0 missed frames 1 and 2: three identical rects must collapse */
    assert(n == 1 && out[0].x == 10 && out[0].w == 40);
}

int main(int argc, char **argv)
{
    check_fill_vs_put(PDC_FMT_RGBA8); check_fill_vs_put(PDC_FMT_RGB8); check_fill_vs_put(PDC_FMT_RGB565);
    check_gfx(PDC_FMT_RGBA8); check_gfx(PDC_FMT_RGB8); check_gfx(PDC_FMT_RGB565);
    check_gradient_align(PDC_FMT_RGB8); check_gradient_align(PDC_FMT_RGB565); check_gradient_align(PDC_FMT_RGBA8);
    check_double();
    check_damage(1, 1); check_damage(1, 0); check_damage(0, 0);
    check_damage_bottom();
    check_merge();
    check_vsync();
    render_all(argc > 1 ? argv[1] : "build");
    printf("GFXHASH %08X\n", gfx_selftest_hash(scratch_mem));
    puts("gfx_test ok");
    return 0;
}
