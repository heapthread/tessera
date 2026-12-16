#include "home_view.h"

const char *const home_items[HOME_ITEM_COUNT] = { "Apps & games", "SD card browser", "Kernel monitor", "Graphics test", "Theme: dark", "Present: hw flip", "Fast VRAM: on", "VSync: timed", "Fast text: off", "New settle: on", "Touch: off", "Reset counters", "About Tessera" };

#define SM (&gfx_font_small)
#define NM (&gfx_font_normal)
#define TT (&gfx_font_title)

static void fmt_uptime(char *d, uint32_t cap, uint32_t s)
{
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

static void card_title(gfx_t *g, int32_t x, int32_t y, const char *s) { gfx_text_bg(g, ui_theme->panel); gfx_text(g, SM, x, y, ui_theme->accent, s); gfx_text_bg_off(g); }


/* ---- Apps page (M6) ---- */
static uint32_t icon_argb[48 * 48];

static uint32_t rgb565_to_argb(uint32_t v)
{
    uint32_t r = (v >> 11) & 31u, g = (v >> 5) & 63u, b = v & 31u;
    return 0xFF000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
}

/* the app's icon at 1x or 2x, or a coloured tile with a letter when it has none */
static void draw_icon(gfx_t *g, int32_t x, int32_t y, uint32_t scale, const home_app_row_t *r)
{
    const ui_theme_t *t = ui_theme;
    int32_t s = 24 * (int32_t)scale;
    if (r->icon565) {
        for (uint32_t j = 0; j < 24; j++)
            for (uint32_t i = 0; i < 24; i++) {
                uint32_t c = rgb565_to_argb(r->icon565[j * 24 + i]);
                if (scale == 1) icon_argb[j * 24 + i] = c;
                else { uint32_t o = (j * 2) * 48 + i * 2; icon_argb[o] = icon_argb[o + 1] = icon_argb[o + 48] = icon_argb[o + 49] = c; }
            }
        gfx_blit_argb(g, x, y, icon_argb, s, s);
        return;
    }
    uint32_t col = r->kind_id == 1 ? t->accent : r->kind_id == 2 ? 0xB05CF0 : 0x34D9B0;
    char l[2] = { r->kind_id == 1 ? 'T' : r->kind_id == 2 ? 'H' : 'G', 0 };
    gfx_round_fill(g, x, y, s, s, 5, col);
    gfx_text_bg(g, col);
    gfx_text_center(g, scale == 1 ? &gfx_font_normal : &gfx_font_title, x, y + (s - (scale == 1 ? gfx_font_normal.height : gfx_font_title.height)) / 2, s, 0xFFFFFF, l);
    gfx_text_bg_off(g);
}

static void draw_apps_top(gfx_t *g, const home_t *h)
{
    const ui_theme_t *t = ui_theme;
    const home_apps_t *a = h->apps;
    char b[64];
    ui_panel(g, 12, 38, 376, 84, 0);
    if (!a || !a->n) {
        gfx_text_bg(g, t->panel);
        gfx_text(g, NM, 28, 56, t->text, !a || a->scan == APPS_SCAN_NONE ? "Opening the app list..." : a->scan == APPS_SCAN_RUNNING ? "Scanning the SD card..." : a->scan == APPS_SCAN_FAILED ? "No SD card list" : "Nothing found");
        gfx_text(g, SM, 28, 80, t->dim, "Tessera apps: /tessera/apps/NAME.elf   Homebrew: /3ds");
        gfx_text(g, SM, 28, 94, t->dim, "Games: /Nintendo 3DS/.../title/00040000");
        gfx_text_bg_off(g);
    } else {
        const home_app_row_t *r = &a->rows[h->asel < (int)a->n ? h->asel : 0];
        draw_icon(g, 24, 54, 2, r);
        gfx_text_bg(g, t->panel);
        gfx_text_fit(g, TT, 84, 44, 290, t->text, r->name);
        gfx_text(g, SM, 84, 72, t->accent, r->kind);
        gfx_text_fit(g, SM, 84, 86, 296, t->dim, r->path[0] ? r->path : "(path is inside the encrypted title)");
        gfx_text_fit(g, SM, 84, 100, 296, t->dim, r->extra);
        gfx_text_bg_off(g);
    }
    ui_panel(g, 12, 128, 376, 102, 0);
    gfx_text_bg(g, t->panel);
    uint32_t col = a && a->run == APPS_RUN_FAILED ? t->bad : a && a->run == APPS_RUN_OK ? t->good : t->text;
    if (a && a->run != APPS_RUN_IDLE) {
        gfx_text_fit(g, NM, 24, 134, 352, col, a->run_msg);
        gfx_text_fit(g, SM, 24, 152, 352, t->dim, a->run_msg2);
        for (uint32_t i = 0; i < a->nout && i < HOME_OUT_LINES; i++) gfx_text_fit(g, SM, 24, 168 + (int32_t)i * 12, 352, t->text, a->out[i]);
    } else {
        gfx_text_fit(g, NM, 24, 134, 352, a && a->scan == APPS_SCAN_FAILED ? t->bad : t->text, a && a->scan_msg[0] ? a->scan_msg : "Select an entry on the bottom screen");
        b[0] = 0;
        if (a && a->scan == APPS_SCAN_DONE) {
            ui_catu(b, sizeof b, a->n_tessera); ui_cat(b, sizeof b, " Tessera  ");
            ui_catu(b, sizeof b, a->n_3dsx); ui_cat(b, sizeof b, " homebrew  "); ui_catu(b, sizeof b, a->n_title); ui_cat(b, sizeof b, " titles");
            gfx_text(g, SM, 24, 154, t->dim, b);
        }
        gfx_text(g, SM, 24, 176, t->dim, "A launch   Y rescan   B back");
        gfx_text(g, SM, 24, 190, t->dim, "Tessera apps run in user mode. Games and homebrew:");
        gfx_text(g, SM, 24, 204, t->dim, "launching is not available yet; you return to home.");
    }
    gfx_text_bg_off(g);
}

static void draw_apps_bottom(gfx_t *g, const home_t *h)
{
    const ui_theme_t *t = ui_theme;
    const home_apps_t *a = h->apps;
    ui_titlebar(g, "Apps", h->touch_on ? "tap: select / open   title: back" : "A open   Y rescan   B back");
    if (!a || !a->n) {
        gfx_text_center(g, NM, 0, 100, 320, t->dim, !a || a->scan == APPS_SCAN_NONE ? "..." : a->scan == APPS_SCAN_RUNNING ? "Scanning..." : "No apps found");
        return;
    }
    const int rows = 5, rowh = 34, x = 10, w = 300;
    for (int i = 0; i < rows && h->atop + i < (int)a->n; i++) {
        int idx = h->atop + i; int32_t yy = 38 + i * rowh; int f = idx == h->asel;
        const home_app_row_t *r = &a->rows[idx];
        gfx_round_fill(g, x, yy, w - 8, rowh - 3, 5, f ? t->accent : t->panel);
        if (f) gfx_round_frame(g, x, yy, w - 8, rowh - 3, 5, gfx_mix(t->accent, 0xFFFFFF, 90));
        draw_icon(g, x + 6, yy + 3, 1, r);
        gfx_text_bg(g, f ? t->accent : t->panel);
        gfx_text_fit(g, NM, x + 38, yy + 1, w - 62, f ? 0xFFFFFF : t->text, r->name);
        gfx_text_fit(g, SM, x + 38, yy + 17, w - 62, f ? 0xE8EEFF : t->dim, r->sub);
        gfx_text_bg_off(g);
    }
    ui_scrollbar(g, x + w - 5, 38, rows * rowh - 3, rows, (int32_t)a->n, h->atop);
}

void home_draw_top(gfx_t *g, const home_t *h)
{
    const ui_theme_t *t = ui_theme;
    char b[48], u[16];
    ui_background(g);
    fmt_uptime(u, sizeof u, h->sec);
    b[0] = 0; ui_cat(b, sizeof b, h->build ? "M6 " : "M6 GRAPHICS  UP "); if (h->build) { ui_cat(b, sizeof b, h->build); ui_cat(b, sizeof b, "  UP "); } ui_cat(b, sizeof b, u);
    ui_titlebar(g, h->page == HOME_PAGE_GFX ? "Graphics test" : h->page == HOME_PAGE_ABOUT ? "About" : h->page == HOME_PAGE_APPS ? "Apps & games" : "Tessera", b);
    if (h->page == HOME_PAGE_APPS && h->sd_busy) ui_badge(g, 178, 6, "SD READ", t->bad);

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
    if (h->page == HOME_PAGE_APPS) {
        draw_apps_top(g, h);
        return;
    }
    if (h->page == HOME_PAGE_ABOUT) {
        logo(g, 20, 48, 0);
        gfx_text(g, TT, 132, 44, t->text, "Tessera");
        gfx_text(g, NM, 132, 76, t->dim, "A bare-metal OS for the 3DS");
        gfx_text(g, SM, 132, 100, t->text, "Boots from the SD card via a .firm file.");
        gfx_text(g, SM, 132, 116, t->text, "Never writes to NAND.");
        gfx_text(g, SM, 132, 132, t->text, "Preemptive kernel, SD + FAT/exFAT, gfx.");
        gfx_text(g, SM, 20, 160, t->dim, "Font: DejaVu Sans (Bitstream Vera licence).");
        gfx_text(g, SM, 20, 176, t->dim, "M6: app launcher and ELF app loader (PIE, user mode).");
        return;
    }
    logo(g, 18, 44, 0);   /* static: an animated logo kept the top screen redrawing every frame */
    gfx_text(g, TT, 130, 40, t->text, "Tessera");
    gfx_text(g, NM, 130, 70, t->dim, "custom OS for the Nintendo 3DS");
    int32_t bx = 130;
    b[0] = 0; ui_cat(b, sizeof b, "D-CACHE "); ui_cat(b, sizeof b, h->dcache ? "ON" : "OFF");
    ui_badge(g, bx, 96, b, h->dcache ? t->good : t->warn); bx += gfx_text_width(SM, b) + 18;
    ui_badge(g, bx, 96, h->mode_top, t->accent);
    if (h->notice[0]) gfx_text_fit(g, SM, 130, 120, 262, t->warn, h->notice);
    else gfx_text(g, SM, 130, 120, t->dim, "UP/DOWN + A on the bottom screen");

    /* three info cards */
    ui_panel(g, 12, 150, 122, 80, 0);
    card_title(g, 20, 154, "DISPLAY");
    b[0] = 0; ui_catu(b, sizeof b, h->fps); ui_cat(b, sizeof b, "  LATE "); ui_catu(b, sizeof b, h->late); ui_key_value(g, 20, 168, 106, "FPS", b, h->late ? t->warn : t->text);
    b[0] = 0; ui_catu(b, sizeof b, h->frame_ms); ui_cat(b, sizeof b, " MAX "); ui_catu(b, sizeof b, h->worst_ms); ui_key_value(g, 20, 181, 106, "FRAME", b, h->worst_ms > 18 ? t->warn : t->text);
    b[0] = 0; ui_catu(b, sizeof b, h->draw_ms); ui_cat(b, sizeof b, "+"); ui_catu(b, sizeof b, h->present_ms); ui_cat(b, sizeof b, "+"); ui_catu(b, sizeof b, h->wait_ms);
    ui_key_value(g, 20, 194, 106, "D+P+W", b, t->text);
    b[0] = 0; ui_catu(b, sizeof b, h->dirty_px); ui_cat(b, sizeof b, h->fastmem ? " WC" : " SO"); ui_cat(b, sizeof b, h->vsync == 1 ? " V4" : h->vsync == 3 ? " VC" : " TM"); ui_key_value(g, 20, 207, 106, "PIXELS", b, t->dim);

    ui_panel(g, 139, 150, 122, 80, 0);
    card_title(g, 147, 154, "MEMORY POOL");
    uint32_t used = h->pool_total - h->pool_free;
    ui_progress(g, 147, 174, 106, 10, used, h->pool_total ? h->pool_total : 1, t->accent);
    b[0] = 0; ui_catu(b, sizeof b, used); ui_cat(b, sizeof b, " / "); ui_catu(b, sizeof b, h->pool_total);
    gfx_text_bg(g, t->panel);
    gfx_text_center(g, SM, 139, 190, 122, t->text, b);
    gfx_text_center(g, SM, 139, 207, 122, t->dim, "4 KiB pages used");
    gfx_text_bg_off(g);

    ui_panel(g, 266, 150, 122, 80, 0);
    card_title(g, 274, 154, "KERNEL");
    b[0] = 0; ui_catu(b, sizeof b, h->switches); ui_key_value(g, 274, 168, 106, "SWITCHES", b, t->text);
    ui_key_value(g, 274, 181, 106, "TOP", h->mode_top, t->text);
    ui_key_value(g, 274, 194, 106, "BOTTOM", h->mode_bot, t->text);
    b[0] = 0; ui_catu(b, sizeof b, h->bot_ms); ui_cat(b, sizeof b, " ms"); ui_key_value(g, 274, 207, 106, "BOT DRAW", b, t->dim);
}

static void tenths(char *b, uint32_t n, uint32_t v) { ui_catu(b, n, v / 10u); ui_cat(b, n, "."); ui_catu(b, n, v % 10u); }

/* two lines: worst frame of the last 2 s, split into time spent in primitives (ms). R = rounded shapes, REST = everything else */
static void prof_line(gfx_t *g, int32_t x, int32_t y, const char *name, const uint32_t *p)
{
    const ui_theme_t *t = ui_theme;
    char b[64]; uint32_t sum = 0;
    for (int i = 0; i < GFX_PROF_N; i++) sum += p[i];
    b[0] = 0; ui_cat(b, sizeof b, name); ui_cat(b, sizeof b, " WORST "); tenths(b, sizeof b, p[GFX_PROF_N]); ui_cat(b, sizeof b, " MS  RECTS "); ui_catu(b, sizeof b, p[GFX_PROF_N + 1]);
    ui_cat(b, sizeof b, "  "); ui_catu(b, sizeof b, p[GFX_PROF_N + 2]); ui_cat(b, sizeof b, " KPX");
    gfx_text(g, &gfx_font_small, x, y, t->text, b);
    b[0] = 0; ui_cat(b, sizeof b, "FILL "); tenths(b, sizeof b, p[0]); ui_cat(b, sizeof b, " GRAD "); tenths(b, sizeof b, p[1]); ui_cat(b, sizeof b, " RND "); tenths(b, sizeof b, p[2]);
    ui_cat(b, sizeof b, " TXT "); tenths(b, sizeof b, p[3]); ui_cat(b, sizeof b, " IMG "); tenths(b, sizeof b, p[4]);
    gfx_text(g, &gfx_font_small, x, y + 13, t->dim, b);
    (void)sum;
}

void home_draw_bottom(gfx_t *g, home_t *h)
{
    const ui_theme_t *t = ui_theme;
    char b[48];
    ui_background(g);
    if (h->page == HOME_PAGE_GFX) {
        ui_titlebar(g, "Benchmark", "A: run again   B: back");
        static const char *const names[HOME_BENCH_N] = { "20 full-screen fills", "4 full-screen alpha fills", "60 lines of text", "50 ARGB blits (64x64)", "10 full gradients", "Raw write 288 KB x4", "Raw read 72 KB" };
        for (int i = 0; i < HOME_BENCH_N; i++) {
            int32_t y = 36 + i * 24;
            ui_panel(g, 10, y, 300, 21, 0);
            gfx_text_bg(g, t->panel);
            gfx_text(g, NM, 18, y + 2, t->text, names[i]);
            b[0] = 0;
            if (h->bench_valid) { ui_catu(b, sizeof b, h->bench[i]); ui_cat(b, sizeof b, " ms"); } else ui_cat(b, sizeof b, "...");
            gfx_text_right(g, NM, 302, y + 2, h->bench_valid ? t->good : t->dim, b);
            gfx_text_bg_off(g);
        }
        gfx_text(g, SM, 12, 208, t->dim, h->fastmem ? "VRAM is write-combining. Lower is better." : "VRAM is strongly ordered. Lower is better.");
        gfx_text(g, SM, 12, 224, t->dim, h->bench_valid ? "Photograph this screen to compare builds." : "Running...");
        return;
    }
    if (h->page == HOME_PAGE_ABOUT) {
        ui_titlebar(g, "About", "B: back");
        static const char *const syn[4] = { "TIMED", "BIT4", "?", "VCNT" };
        gfx_text(g, NM, 12, 34, t->text, "Screens");
        b[0] = 0; ui_cat(b, sizeof b, "TOP 400x240 "); ui_cat(b, sizeof b, h->mode_top); ui_cat(b, sizeof b, " x"); ui_catu(b, sizeof b, (uint32_t)h->nbuf_top);
        ui_cat(b, sizeof b, " SYNC "); ui_cat(b, sizeof b, syn[h->vsync & 3]); ui_cat(b, sizeof b, " ("); ui_catu(b, sizeof b, (uint32_t)h->probe_top); ui_cat(b, sizeof b, ")");
        gfx_text(g, SM, 12, 52, t->dim, b);
        b[0] = 0; ui_cat(b, sizeof b, "BOT 320x240 "); ui_cat(b, sizeof b, h->mode_bot);
        ui_cat(b, sizeof b, " SYNC "); ui_cat(b, sizeof b, syn[h->vsync_bot & 3]); ui_cat(b, sizeof b, " ("); ui_catu(b, sizeof b, (uint32_t)h->probe_bot); ui_cat(b, sizeof b, ")");
        gfx_text(g, SM, 12, 65, t->dim, b);
        gfx_text(g, NM, 12, 84, t->text, "Frame statistics");
        b[0] = 0; ui_cat(b, sizeof b, "LATE "); ui_catu(b, sizeof b, h->late); ui_cat(b, sizeof b, " MISSED "); ui_catu(b, sizeof b, h->missed); ui_cat(b, sizeof b, " HEAVY "); ui_catu(b, sizeof b, h->late_heavy);
        ui_cat(b, sizeof b, " FB "); ui_catu(b, sizeof b, h->fallbacks_top); ui_cat(b, sizeof b, "/"); ui_catu(b, sizeof b, h->fallbacks_bot);
        gfx_text(g, SM, 12, 102, t->dim, b);
        b[0] = 0; ui_cat(b, sizeof b, "WORST "); ui_catu(b, sizeof b, h->worst_ms); ui_cat(b, sizeof b, " MS = DRAW "); ui_catu(b, sizeof b, h->wf_draw);
        ui_cat(b, sizeof b, " BOT "); ui_catu(b, sizeof b, h->wf_bot); ui_cat(b, sizeof b, " PRES "); ui_catu(b, sizeof b, h->wf_pres);
        gfx_text(g, SM, 12, 115, t->dim, b);
        b[0] = 0; ui_cat(b, sizeof b, "MS <=16:"); ui_catu(b, sizeof b, h->hist[0]); ui_cat(b, sizeof b, " 17:"); ui_catu(b, sizeof b, h->hist[1]); ui_cat(b, sizeof b, " 18:"); ui_catu(b, sizeof b, h->hist[2]);
        ui_cat(b, sizeof b, " 19:"); ui_catu(b, sizeof b, h->hist[3]); ui_cat(b, sizeof b, " 20-24:"); ui_catu(b, sizeof b, h->hist[4]); ui_cat(b, sizeof b, " 25+:"); ui_catu(b, sizeof b, h->hist[5]);
        gfx_text(g, SM, 12, 128, t->dim, b);
        b[0] = 0; ui_cat(b, sizeof b, "MISS "); ui_catu(b, sizeof b, h->miss[0]); ui_cat(b, sizeof b, "MS W "); ui_catu(b, sizeof b, h->miss[1]); ui_cat(b, sizeof b, " T "); ui_catu(b, sizeof b, h->miss[2]);
        ui_cat(b, sizeof b, " B "); ui_catu(b, sizeof b, h->miss[3]); ui_cat(b, sizeof b, " P "); ui_catu(b, sizeof b, h->miss[4]); ui_cat(b, sizeof b, " CPU "); ui_catu(b, sizeof b, h->miss[5]);
        ui_cat(b, sizeof b, " SW "); ui_catu(b, sizeof b, h->miss[6]); ui_cat(b, sizeof b, " PRE "); ui_catu(b, sizeof b, h->preempted);
        gfx_text(g, SM, 12, 138, t->dim, b);
        b[0] = 0; ui_cat(b, sizeof b, "VCOUNT MAX "); ui_catu(b, sizeof b, h->vmax); ui_cat(b, sizeof b, "  VIRQ LINE "); ui_catu(b, sizeof b, h->vline);
        gfx_text(g, SM, 12, 151, t->dim, b);
        prof_line(g, 12, 168, "BOT", h->pf_b);
        prof_line(g, 12, 194, "TOP", h->pf_t);
        b[0] = 0; ui_cat(b, sizeof b, "BUILD "); ui_cat(b, sizeof b, h->build ? h->build : "-"); ui_cat(b, sizeof b, "   FAST TEXT "); ui_cat(b, sizeof b, gfx_opt_fasttext ? "ON" : "OFF");
        ui_cat(b, sizeof b, "  SETTLE "); ui_cat(b, sizeof b, gfx_opt_settle2 ? "NEW" : "OLD");
        gfx_text(g, SM, 12, 222, t->dim, b);
        return;
    }
    if (h->page == HOME_PAGE_APPS) { draw_apps_bottom(g, h); return; }
    ui_titlebar(g, "Home", h->touch_on ? "tap or A" : "A: open");
    char items[HOME_ITEM_COUNT][24];
    const char *ptr[HOME_ITEM_COUNT];
    for (int i = 0; i < HOME_ITEM_COUNT; i++) {
        items[i][0] = 0;
        ui_cat(items[i], sizeof items[i], i == HOME_ITEM_THEME ? (ui_theme == &ui_theme_dark ? "Theme: dark" : "Theme: light")
                                         : i == HOME_ITEM_PRESENT ? (h->mode_top[0] == 'H' ? "Present: hw flip" : "Present: copy")
                                         : i == HOME_ITEM_FASTMEM ? (h->fastmem ? "Fast VRAM: on" : "Fast VRAM: off")
                                         : i == HOME_ITEM_TOUCH ? (h->touch_on ? "Touch: on" : "Touch: off")
                                         : i == HOME_ITEM_FASTTEXT ? (gfx_opt_fasttext ? "Fast text: on" : "Fast text: off")
                                         : i == HOME_ITEM_SETTLE2 ? (gfx_opt_settle2 ? "New settle: on" : "New settle: on")
                                         : i == HOME_ITEM_VSYNC ? (h->vsync == 1 ? "VSync: bit4" : h->vsync == 3 ? "VSync: vcount" : "VSync: timed") : home_items[i]);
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
    {   /* raw memory speed of the draw target: 4 x 288 KB of word writes, 72 KB of word reads (volatile: no merging by the compiler) */
        volatile uint32_t *m = (volatile uint32_t *)(void *)g->fb.base;
        uint32_t words = g->fb.stride * g->fb.width >> 2, w = words < 72000u ? words : 72000u, sum = 0;
        t0 = gfx_ms();
        for (int k = 0; k < 4; k++) for (uint32_t i = 0; i < w; i++) m[i] = 0x55AA55AAu + i;
        h->bench[5] = gfx_ms() - t0;
        t0 = gfx_ms();
        for (uint32_t i = 0; i < w >> 2; i++) sum += m[i];
        h->bench[6] = gfx_ms() - t0 + (sum == 0x12345678u);
    }
    h->bench_valid = 1;
}

/* ---- damage tracking for the top screen ---- */
static int add(gfx_rect_t *o, int n, int32_t x, int32_t y, int32_t w, int32_t hh)
{
    if (n < HOME_MAX_RECTS) o[n] = (gfx_rect_t){ x, y, w, hh };
    return n < HOME_MAX_RECTS ? n + 1 : n;
}

int home_dirty_top(const home_t *p, const home_t *c, int full, gfx_rect_t *o)
{
    int n = 0;
    if (full || p->page != c->page || p->mode_top != c->mode_top || p->dcache != c->dcache || p->fastmem != c->fastmem || p->vsync != c->vsync || p->vsync_bot != c->vsync_bot) {
        o[0] = (gfx_rect_t){ 0, 0, 400, 240 };
        return 1;
    }
    if (p->sec != c->sec) n = add(o, n, 200, 0, 200, 28);                       /* title bar clock */
    if (c->page == HOME_PAGE_APPS) {
        if (p->sd_busy != c->sd_busy) n = add(o, n, 170, 0, 70, 28);
        if (p->asel != c->asel || p->apps_gen != c->apps_gen) n = add(o, n, 0, 29, 400, 211);
        return n;
    }
    if (p->notice_gen != c->notice_gen) n = add(o, n, 126, 114, 270, 26);
    if (c->page == HOME_PAGE_GFX) {
        n = add(o, n, 218, 36, 170, 52);                                        /* animated discs */
        n = add(o, n, 12, 208, 190, 10);                                        /* progress bar */
        return n;
    }
    if (c->page == HOME_PAGE_ABOUT) return n;
    if (p->fps != c->fps || p->frame_ms != c->frame_ms || p->present_ms != c->present_ms || p->draw_ms != c->draw_ms ||
        p->wait_ms != c->wait_ms || p->dirty_px != c->dirty_px || p->worst_ms != c->worst_ms || p->late != c->late)
        n = add(o, n, 14, 164, 118, 64);                                         /* display card values */
    if (p->pool_free != c->pool_free) n = add(o, n, 141, 164, 118, 64);          /* memory card */
    if (p->switches != c->switches || p->bot_ms != c->bot_ms) n = add(o, n, 268, 164, 118, 64);   /* kernel card values */
    return n;
}

void home_scroll(home_t *h)
{
    const int rows = 5;
    if (h->page == HOME_PAGE_APPS) {
        int n = h->apps ? (int)h->apps->n : 0;
        if (h->asel >= n) h->asel = n ? n - 1 : 0;
        if (h->asel < h->atop) h->atop = h->asel;
        if (h->asel >= h->atop + rows) h->atop = h->asel - rows + 1;
        if (h->atop < 0) h->atop = 0;
        return;
    }
    if (h->sel < h->top) h->top = h->sel;
    if (h->sel >= h->top + rows) h->top = h->sel - rows + 1;
    if (h->top < 0) h->top = 0;
}

/* bottom screen: the menu list only repaints the rows whose highlight changed */
int home_dirty_bottom(const home_t *p, const home_t *c, int full, gfx_rect_t *o)
{
    int n = 0;
    if (full || p->page != c->page || p->mode_top != c->mode_top || p->mode_bot != c->mode_bot || p->fastmem != c->fastmem || p->vsync != c->vsync || p->vsync_bot != c->vsync_bot) {
        o[0] = (gfx_rect_t){ 0, 0, 320, 240 };
        return 1;
    }
    if (c->page == HOME_PAGE_GFX) {
        int diff = p->bench_valid != c->bench_valid;
        for (int i = 0; i < HOME_BENCH_N; i++) diff |= p->bench[i] != c->bench[i];
        if (diff) { o[0] = (gfx_rect_t){ 0, 0, 320, 240 }; return 1; }
        return 0;
    }
    if (c->page == HOME_PAGE_ABOUT) {
        if (p->preempted != c->preempted || p->miss[0] != c->miss[0] || p->late != c->late || p->missed != c->missed || p->late_heavy != c->late_heavy || p->worst_ms != c->worst_ms || p->fallbacks_top != c->fallbacks_top || p->fallbacks_bot != c->fallbacks_bot || p->wf_draw != c->wf_draw || p->wf_bot != c->wf_bot || p->wf_pres != c->wf_pres)
            { o[0] = (gfx_rect_t){ 0, 82, 320, 58 }; return 1; }
        for (int i = 0; i < 6; i++) if (p->hist[i] != c->hist[i]) { o[0] = (gfx_rect_t){ 0, 82, 320, 58 }; return 1; }
        for (int i = 0; i < HOME_PF_N; i++) if (p->pf_b[i] != c->pf_b[i] || p->pf_t[i] != c->pf_t[i]) { o[0] = (gfx_rect_t){ 0, 164, 320, 54 }; return 1; }
        return 0;
    }
    if (c->page == HOME_PAGE_APPS) {
        if (p->apps_gen != c->apps_gen || p->atop != c->atop || p->touch_on != c->touch_on) { o[0] = (gfx_rect_t){ 0, 0, 320, 240 }; return 1; }
        if (p->asel != c->asel) {
            n = add(o, n, 8, 36 + (p->asel - p->atop) * 34, 304, 34);
            n = add(o, n, 8, 36 + (c->asel - c->atop) * 34, 304, 34);
        }
        return n;
    }
    if (p->touch_on != c->touch_on) { o[0] = (gfx_rect_t){ 0, 0, 320, 240 }; return 1; }
    if (p->top != c->top) { o[0] = (gfx_rect_t){ 8, 36, 304, 176 }; return 1; }      /* list scrolled: repaint the list area */
    if (p->sel != c->sel) {
        n = add(o, n, 8, 36 + (p->sel - p->top) * 34, 304, 34);
        n = add(o, n, 8, 36 + (c->sel - c->top) * 34, 304, 34);
    }
    return n;
}
