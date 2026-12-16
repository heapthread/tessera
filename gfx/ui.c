#include "ui.h"
#include "../ui/text.h"

const ui_theme_t ui_theme_dark = {
    .bg_top = 0x182038, .bg_bot = 0x090B16, .panel = 0x1F2742, .panel_hi = 0x2C3760, .border = 0x3A4678,
    .accent = 0x4F94FF, .accent_dim = 0x2B5BA8, .text = 0xF2F5FF, .dim = 0x8F99BD,
    .good = 0x4ADE80, .warn = 0xFFC857, .bad = 0xFF5D6E,
};
const ui_theme_t ui_theme_light = {
    .bg_top = 0xEDF1FA, .bg_bot = 0xC9D3EA, .panel = 0xFFFFFF, .panel_hi = 0xDCE7FF, .border = 0xAAB6D6,
    .accent = 0x2F6FE0, .accent_dim = 0x9DBCF2, .text = 0x182038, .dim = 0x5C6788,
    .good = 0x1E9E52, .warn = 0xC98A00, .bad = 0xD33A4D,
};
const ui_theme_t *ui_theme = &ui_theme_dark;

/* ARM11 has no divide instruction and the build has no libgcc: bitwise long division */
static uint32_t udiv(uint32_t n, uint32_t d)
{
    uint32_t q = 0, r = 0;
    if (!d) return 0;
    for (int i = 31; i >= 0; i--) { r = (r << 1) | ((n >> i) & 1u); if (r >= d) { r -= d; q |= 1u << i; } }
    return q;
}

char *ui_cat(char *d, uint32_t cap, const char *s)
{
    uint32_t n = 0; while (d[n]) n++;
    while (*s && n + 1 < cap) d[n++] = *s++;
    d[n] = 0; return d;
}
char *ui_catu(char *d, uint32_t cap, uint32_t v) { char b[12]; fmt_u32(b, v); return ui_cat(d, cap, b); }
char *ui_cath(char *d, uint32_t cap, uint32_t v) { char b[12]; fmt_hex32(b, v); return ui_cat(d, cap, b); }

void ui_background(gfx_t *g) { gfx_vgradient(g, 0, 0, (int32_t)g->fb.width, (int32_t)g->fb.height, ui_theme->bg_top, ui_theme->bg_bot); }

void ui_panel(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, int focused)
{
    const ui_theme_t *t = ui_theme;
    gfx_round_fill(g, x, y + 1, w, h, 6, gfx_mix(t->bg_bot, 0x000000, 90));      /* soft shadow */
    gfx_round_fill(g, x, y, w, h, 6, focused ? t->panel_hi : t->panel);
    gfx_round_frame(g, x, y, w, h, 6, focused ? t->accent : t->border);
}

void ui_titlebar(gfx_t *g, const char *title, const char *right)
{
    const ui_theme_t *t = ui_theme;
    int32_t w = (int32_t)g->fb.width;
    gfx_vgradient(g, 0, 0, w, 28, gfx_mix(t->panel_hi, 0xFFFFFF, 18), t->panel);
    gfx_hline(g, 0, 28, w, t->accent);
    gfx_text(g, &gfx_font_title, 10, 2, t->text, title);
    if (right) gfx_text_right(g, &gfx_font_small, w - 10, 8, t->dim, right);
}

void ui_button(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, const char *label, int focused)
{
    const ui_theme_t *t = ui_theme;
    gfx_round_fill(g, x, y, w, h, 5, focused ? t->accent : t->panel);
    gfx_round_frame(g, x, y, w, h, 5, focused ? gfx_mix(t->accent, 0xFFFFFF, 90) : t->border);
    gfx_text_bg(g, focused ? t->accent : t->panel);
    gfx_text_center(g, &gfx_font_normal, x, y + (h - gfx_font_normal.height) / 2, w, focused ? 0xFFFFFF : t->text, label);
    gfx_text_bg_off(g);
}

void ui_progress(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t value, uint32_t max, uint32_t color)
{
    const ui_theme_t *t = ui_theme;
    int32_t r = h / 2;
    gfx_round_fill(g, x, y, w, h, r, t->bg_bot);
    if (max == 0) return;
    if (value > max) value = max;
    uint32_t fw = 0, step = (uint32_t)w;
    /* fw = w * value / max without a divide: binary search on fw */
    uint32_t lo = 0, hi = step;
    while (lo < hi) { uint32_t mid = (lo + hi + 1) >> 1; if ((uint64_t)mid * max <= (uint64_t)value * step) lo = mid; else hi = mid - 1; }
    fw = lo;
    if (fw >= 2) gfx_round_fill(g, x, y, (int32_t)fw, h, r, color);
}

void ui_badge(gfx_t *g, int32_t x, int32_t y, const char *label, uint32_t color)
{
    int32_t w = gfx_text_width(&gfx_font_small, label) + 12;
    gfx_round_fill(g, x, y, w, 15, 7, color);
    gfx_text_bg(g, color);
    gfx_text(g, &gfx_font_small, x + 6, y + 1, 0x101420, label);
    gfx_text_bg_off(g);
}

void ui_list(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t rowh, int32_t rows, const char *const *items, int32_t n, int32_t sel, int32_t *top)
{
    const ui_theme_t *t = ui_theme;
    if (sel < *top) *top = sel;
    if (sel >= *top + rows) *top = sel - rows + 1;
    if (*top < 0) *top = 0;
    for (int32_t i = 0; i < rows && *top + i < n; i++) {
        int32_t idx = *top + i, yy = y + i * rowh;
        int f = idx == sel;
        gfx_round_fill(g, x, yy, w - 8, rowh - 3, 5, f ? t->accent : t->panel);
        if (f) gfx_round_frame(g, x, yy, w - 8, rowh - 3, 5, gfx_mix(t->accent, 0xFFFFFF, 90));
        gfx_text_bg(g, f ? t->accent : t->panel);
        gfx_text_fit(g, &gfx_font_normal, x + 10, yy + (rowh - 3 - gfx_font_normal.height) / 2, w - 30, f ? 0xFFFFFF : t->text, items[idx]);
        gfx_text_bg_off(g);
    }
    if (n > rows) {                                    /* scroll bar */
        int32_t th = rows * rowh - 3, bh = (int32_t)udiv((uint32_t)(th * rows), (uint32_t)n); if (bh < 12) bh = 12;
        int32_t by = y + (int32_t)udiv((uint32_t)((th - bh) * *top), (uint32_t)(n - rows));
        gfx_round_fill(g, x + w - 5, y, 4, th, 2, t->panel);
        gfx_round_fill(g, x + w - 5, by, 4, bh, 2, t->dim);
    }
}

void ui_scrollbar(gfx_t *g, int32_t x, int32_t y, int32_t th, int32_t rows, int32_t n, int32_t top)
{
    const ui_theme_t *t = ui_theme;
    if (n <= rows) return;
    int32_t bh = (int32_t)udiv((uint32_t)(th * rows), (uint32_t)n); if (bh < 12) bh = 12;
    int32_t by = y + (int32_t)udiv((uint32_t)((th - bh) * top), (uint32_t)(n - rows));
    gfx_round_fill(g, x, y, 4, th, 2, t->panel);
    gfx_round_fill(g, x, by, 4, bh, 2, t->dim);
}

void ui_key_value(gfx_t *g, int32_t x, int32_t y, int32_t w, const char *key, const char *value, uint32_t vcolor)
{
    gfx_text_bg(g, ui_theme->panel);                         /* only used inside cards */
    gfx_text(g, &gfx_font_small, x, y, ui_theme->dim, key);
    gfx_text_right(g, &gfx_font_small, x + w, y, vcolor, value);
    gfx_text_bg_off(g);
}
