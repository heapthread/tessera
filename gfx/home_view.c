#include "home_view.h"

const char *const home_items[HOME_ITEM_COUNT] = { "SD card browser", "Kernel monitor", "Graphics test", "Theme: dark", "Present: hw flip", "About Tessera" };

#define SM (&gfx_font_small)
#define NM (&gfx_font_normal)
#define TT (&gfx_font_title)

static void fmt_uptime(char *d, uint32_t cap, uint32_t ms)
{
    uint32_t s = 0;
    while (ms >= 1000) { ms -= 1000; s++; }
    uint32_t m = 0;
    while (s >= 60) { s -= 60; m++; }
    d[0] = 0;
    ui_catu(d, cap, m); ui_cat(d, cap, s < 10 ? ":0" : ":"); ui_catu(d, cap, s);
}

static uint32_t tri(uint32_t phase)            /* triangle wave 0..255 of a 0..511 phase */
{
    phase &= 511u;
    return phase < 256 ? phase : 511 - phase;
}

/* The Tessera mark: a 3x3 mosaic of tiles that pulse in a travelling wave. */
static void logo(gfx_t *g, int32_t x, int32_t y, uint32_t ms)
{
    static const uint32_t col[9] = { 0x4F94FF, 0x7C6CFF, 0xB05CF0, 0x3FC1FF, 0xFFFFFF, 0xFF6AB0, 0x34D9B0, 0x5CE07A, 0xFFC857 };
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            uint32_t k = (uint32_t)(j * 3 + i), p = tri((ms >> 2) + (uint32_t)(i + j) * 70u);
            uint32_t c = k == 4 ? gfx_mix(ui_theme->accent, 0xFFFFFF, p >> 1) : gfx_mix(col[k], 0x000000, 90 - (p >> 2));
            gfx_round_fill(g, x + i * 32, y + j * 32, 28, 28, 5, c);
        }
}

static void card_title(gfx_t *g, int32_t x, int32_t y, const char *s) { gfx_text(g, SM, x, y, ui_theme->accent, s); }

void home_draw_top(gfx_t *g, const home_t *h)
{
    const ui_theme_t *t = ui_theme;
    char b[48], u[16];
    ui_background(g);
    fmt_uptime(u, sizeof u, h->ms);
    b[0] = 0; ui_cat(b, sizeof b, "M5 GRAPHICS  UP "); ui_cat(b, sizeof b, u);
    ui_titlebar(g, h->page == HOME_PAGE_GFX ? "Graphics test" : h->page == HOME_PAGE_ABOUT ? "About" : "Tessera", b);

    if (h->page == HOME_PAGE_GFX) {
        /* colour ramps */
        static const uint32_t ramp[4][2] = { { 0x000000, 0xFF0000 }, { 0x000000, 0x00FF00 }, { 0x000000, 0x0000FF }, { 0x000000, 0xFFFFFF } };
        for (int r = 0; r < 4; r++)
            for (int i = 0; i < 32; i++)
                gfx_fill(g, 12 + i * 6, 38 + r * 12, 6, 11, gfx_mix(ramp[r][0], ramp[r][1], (uint32_t)(i * 8 + (i >> 2))));
        gfx_frame(g, 11, 37, 194, 50, t->border);
        /* alpha: three overlapping translucent discs */
        gfx_fill(g, 218, 36, 170, 52, t->panel);
        uint32_t k = tri(h->ms >> 3);
        gfx_disc(g, 250, 62, 20, 0xFF4040); gfx_disc(g, 276 + (int32_t)(k >> 5), 62, 20, 0x40FF40); gfx_disc(g, 263, 52 + (int32_t)(k >> 5), 20, 0x4060FF);
        gfx_fill_alpha(g, 300, 40, 84, 44, 0xFFFFFF, 90);
        gfx_text(g, SM, 306, 56, t->text, "ALPHA 35%");
        /* three font sizes */
        gfx_text(g, TT, 12, 94, t->text, "Title 22px Aa 0123");
        gfx_text(g, NM, 12, 124, t->text, "Normal 14px: The quick brown fox jumps");
        gfx_text(g, SM, 12, 144, t->dim, "Small 11px: over the lazy dog 0123456789 !?#%&()");
        /* round shapes */
        for (int i = 0; i < 4; i++) {
            gfx_round_fill(g, 12 + i * 52, 166, 46, 30, 4 + i * 3, i & 1 ? t->accent : t->panel_hi);
            gfx_round_frame(g, 12 + i * 52, 166, 46, 30, 4 + i * 3, t->text);
        }
        ui_button(g, 224, 166, 76, 30, "Button", 0);
        ui_button(g, 308, 166, 76, 30, "Focused", 1);
        ui_progress(g, 12, 208, 190, 10, (h->ms >> 4) & 255, 255, t->good);
        ui_badge(g, 220, 206, "OK", t->good); ui_badge(g, 252, 206, "WARN", t->warn); ui_badge(g, 300, 206, "ERROR", t->bad);
        return;
    }
    if (h->page == HOME_PAGE_ABOUT) {
        logo(g, 20, 48, h->ms);
        gfx_text(g, TT, 132, 44, t->text, "Tessera");
        gfx_text(g, NM, 132, 76, t->dim, "A bare-metal OS for the 3DS");
        gfx_text(g, SM, 132, 100, t->text, "Boots from the SD card via a .firm file.");
        gfx_text(g, SM, 132, 116, t->text, "Never writes to NAND.");
        gfx_text(g, SM, 132, 132, t->text, "Preemptive kernel, SD + FAT/exFAT, gfx.");
        gfx_text(g, SM, 20, 160, t->dim, "Font: DejaVu Sans (Bitstream Vera licence).");
        gfx_text(g, SM, 20, 176, t->dim, "Next: M6 launcher shell and ELF loader.");
        return;
    }
    logo(g, 18, 44, h->ms);
    gfx_text(g, TT, 130, 40, t->text, "Tessera");
    gfx_text(g, NM, 130, 70, t->dim, "custom OS for the Nintendo 3DS");
    int32_t bx = 130;
    b[0] = 0; ui_cat(b, sizeof b, "D-CACHE "); ui_cat(b, sizeof b, h->dcache ? "ON" : "OFF");
    ui_badge(g, bx, 96, b, h->dcache ? t->good : t->warn); bx += gfx_text_width(SM, b) + 18;
    ui_badge(g, bx, 96, h->mode_top, t->accent);
    gfx_text(g, SM, 130, 120, t->dim, "UP/DOWN + A on the bottom screen");

    /* three info cards */
    ui_panel(g, 12, 150, 122, 80, 0);
    card_title(g, 20, 154, "DISPLAY");
    b[0] = 0; ui_catu(b, sizeof b, h->fps); ui_key_value(g, 20, 172, 106, "FPS", b, t->text);
    b[0] = 0; ui_catu(b, sizeof b, h->frame_ms); ui_cat(b, sizeof b, " ms"); ui_key_value(g, 20, 187, 106, "FRAME", b, t->text);
    b[0] = 0; ui_catu(b, sizeof b, h->present_ms); ui_cat(b, sizeof b, " ms"); ui_key_value(g, 20, 202, 106, "PRESENT", b, t->text);

    ui_panel(g, 139, 150, 122, 80, 0);
    card_title(g, 147, 154, "MEMORY POOL");
    uint32_t used = h->pool_total - h->pool_free;
    ui_progress(g, 147, 174, 106, 10, used, h->pool_total ? h->pool_total : 1, t->accent);
    b[0] = 0; ui_catu(b, sizeof b, used); ui_cat(b, sizeof b, " / "); ui_catu(b, sizeof b, h->pool_total);
    gfx_text_center(g, SM, 139, 190, 122, t->text, b);
    gfx_text_center(g, SM, 139, 207, 122, t->dim, "4 KiB pages used");

    ui_panel(g, 266, 150, 122, 80, 0);
    card_title(g, 274, 154, "KERNEL");
    b[0] = 0; ui_catu(b, sizeof b, h->switches); ui_key_value(g, 274, 172, 106, "SWITCHES", b, t->text);
    ui_key_value(g, 274, 187, 106, "TOP", h->mode_top, t->text);
    ui_key_value(g, 274, 202, 106, "BOTTOM", h->mode_bot, t->text);
}

void home_draw_bottom(gfx_t *g, home_t *h)
{
    const ui_theme_t *t = ui_theme;
    char b[48];
    ui_background(g);
    if (h->page == HOME_PAGE_GFX) {
        ui_titlebar(g, "Benchmark", "A: run again   B: back");
        static const char *const names[HOME_BENCH_N] = { "20 full-screen fills", "4 full-screen alpha fills", "60 lines of text", "50 ARGB blits (64x64)", "Gradients (10 full)" };
        for (int i = 0; i < HOME_BENCH_N; i++) {
            int32_t y = 40 + i * 30;
            ui_panel(g, 10, y, 300, 26, 0);
            gfx_text(g, NM, 18, y + 4, t->text, names[i]);
            b[0] = 0;
            if (h->bench_valid) { ui_catu(b, sizeof b, h->bench[i]); ui_cat(b, sizeof b, " ms"); } else ui_cat(b, sizeof b, "...");
            gfx_text_right(g, NM, 302, y + 4, h->bench_valid ? t->good : t->dim, b);
        }
        gfx_text(g, SM, 12, 196, t->dim, "Writes go to uncached VRAM; lower is better.");
        gfx_text(g, SM, 12, 212, t->dim, h->bench_valid ? "Photograph this screen to compare builds." : "Running...");
        return;
    }
    if (h->page == HOME_PAGE_ABOUT) {
        ui_titlebar(g, "About", "B: back");
        gfx_text(g, NM, 14, 44, t->text, "Screens");
        b[0] = 0; ui_cat(b, sizeof b, "Top: 400x240  "); ui_cat(b, sizeof b, h->mode_top);
        gfx_text(g, SM, 14, 64, t->dim, b);
        b[0] = 0; ui_cat(b, sizeof b, "Bottom: 320x240  "); ui_cat(b, sizeof b, h->mode_bot);
        gfx_text(g, SM, 14, 80, t->dim, b);
        gfx_text(g, NM, 14, 106, t->text, "Controls");
        gfx_text(g, SM, 14, 126, t->dim, "L at boot: copy present (no hardware flip)");
        gfx_text(g, SM, 14, 142, t->dim, "R at boot: skip this screen, SD browser");
        gfx_text(g, SM, 14, 158, t->dim, "A/X/Y/B/SELECT at boot: as before (M4)");
        b[0] = 0; ui_cat(b, sizeof b, "FRONT "); ui_cath(b, sizeof b, h->fb_addr[0]); ui_cat(b, sizeof b, " "); ui_cath(b, sizeof b, h->fb_addr[1]);
        gfx_text(g, SM, 14, 184, t->dim, b);
        b[0] = 0; ui_cat(b, sizeof b, "SPARE "); ui_cath(b, sizeof b, h->fb_addr[2]); ui_cat(b, sizeof b, " "); ui_cath(b, sizeof b, h->fb_addr[3]);
        gfx_text(g, SM, 14, 200, t->dim, b);
        return;
    }
    ui_titlebar(g, "Home", "A: open");
    char items[HOME_ITEM_COUNT][20];
    const char *ptr[HOME_ITEM_COUNT];
    for (int i = 0; i < HOME_ITEM_COUNT; i++) {
        items[i][0] = 0;
        ui_cat(items[i], sizeof items[i], i == HOME_ITEM_THEME ? (ui_theme == &ui_theme_dark ? "Theme: dark" : "Theme: light")
                                         : i == HOME_ITEM_PRESENT ? (h->mode_top[0] == 'H' ? "Present: hw flip" : "Present: copy") : home_items[i]);
        ptr[i] = items[i];
    }
    ui_list(g, 10, 38, 300, 34, 5, ptr, HOME_ITEM_COUNT, h->sel, &h->top);
    gfx_text_center(g, SM, 0, 214, 320, t->dim, "UP/DOWN move   A open");
}

/* ---- benchmark ---- */
static uint32_t bench_img[64 * 64];

void home_bench(gfx_t *g, home_t *h)
{
    for (uint32_t i = 0; i < 64 * 64; i++) bench_img[i] = ((i & 63u) * 4u << 24) | ((i >> 6) * 4u << 16) | 0x8040FFu;
    uint32_t t0;
    t0 = gfx_ms();
    for (int i = 0; i < 20; i++) gfx_clear(g, 0x102030u + (uint32_t)i);
    h->bench[0] = gfx_ms() - t0;
    t0 = gfx_ms();
    for (int i = 0; i < 4; i++) gfx_fill_alpha(g, 0, 0, (int32_t)g->fb.width, (int32_t)g->fb.height, 0xFFFFFF, 60);
    h->bench[1] = gfx_ms() - t0;
    t0 = gfx_ms();
    for (int i = 0; i < 60; i++) gfx_text(g, NM, 4, (i & 7) * 18, 0xFFFFFF, "The quick brown fox jumps over the lazy dog!!");
    h->bench[2] = gfx_ms() - t0;
    t0 = gfx_ms();
    for (int i = 0; i < 50; i++) gfx_blit_argb(g, 10 + (i & 7) * 40, 10 + (i & 3) * 50, bench_img, 64, 64);
    h->bench[3] = gfx_ms() - t0;
    t0 = gfx_ms();
    for (int i = 0; i < 10; i++) gfx_vgradient(g, 0, 0, (int32_t)g->fb.width, (int32_t)g->fb.height, 0x203060, 0x000010);
    h->bench[4] = gfx_ms() - t0;
    h->bench_valid = 1;
}
