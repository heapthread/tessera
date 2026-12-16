#ifndef TESSERA_UI_H
#define TESSERA_UI_H
/* Theme + basic widgets on top of gfx (M5). All widgets are immediate-mode: draw them every frame. */
#include "gfx.h"

typedef struct {
    uint32_t bg_top, bg_bot;       /* screen background gradient */
    uint32_t panel, panel_hi;      /* card / focused card */
    uint32_t border;
    uint32_t accent, accent_dim;   /* focus colour */
    uint32_t text, dim;
    uint32_t good, warn, bad;
} ui_theme_t;
extern const ui_theme_t *ui_theme;          /* current theme (default: dark) */
extern const ui_theme_t ui_theme_dark, ui_theme_light;

void ui_background(gfx_t *g);
void ui_panel(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, int focused);
void ui_titlebar(gfx_t *g, const char *title, const char *right);   /* 28 px bar across the screen */
void ui_button(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, const char *label, int focused);
void ui_progress(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t value, uint32_t max, uint32_t color);
void ui_badge(gfx_t *g, int32_t x, int32_t y, const char *label, uint32_t color);   /* returns nothing; width = text + 12 */
/* Scrolling list. items: n strings; sel: selected index; *top is the first visible row (updated to keep sel visible). */
void ui_list(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t rowh, int32_t rows, const char *const *items, int32_t n, int32_t sel, int32_t *top);
/* Scroll bar for a list of n rows of which `rows` are visible and `top` is the first; occupies the column at x (4 px wide), th px tall. */
void ui_scrollbar(gfx_t *g, int32_t x, int32_t y, int32_t th, int32_t rows, int32_t n, int32_t top);
void ui_key_value(gfx_t *g, int32_t x, int32_t y, int32_t w, const char *key, const char *value, uint32_t vcolor);

/* tiny string builders (no libc, no division) */
char *ui_cat(char *d, uint32_t cap, const char *s);
char *ui_catu(char *d, uint32_t cap, uint32_t v);
char *ui_cath(char *d, uint32_t cap, uint32_t v);     /* 8 hex digits */

#endif
