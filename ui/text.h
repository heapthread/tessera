#ifndef TESSERA_TEXT_H
#define TESSERA_TEXT_H
#include <stdint.h>
#include "fb.h"
void fb_rect(const fb_t *fb, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb);
/* Draws upper-case text (lower case is folded); advance = 6*scale px. Returns x after the last glyph. */
uint32_t text_draw(const fb_t *fb, uint32_t x, uint32_t y, uint32_t scale, uint32_t fg, const char *s);
/* Formatting without division: writes into buf (>= 11 bytes), returns buf. */
char *fmt_u32(char *buf, uint32_t v);
char *fmt_hex32(char *buf, uint32_t v);   /* 8 digits */
#endif
